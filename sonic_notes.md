# DP83932 SONIC model: rules and their sources

The model was written from the documents below. No emulator, driver, operating
system or FPGA source was opened. One web search, for Apple's address PROM, came
back with an automatic summary that spoke of such code (see "Exposure" at the end).
The PDFs are National's copyright and are not included here; the URLs below are where they came from.

| Tag | Document | URL |
|---|---|---|
| B | National, *DP83932B Systems-Oriented Network Interface Controller* (preliminary), 1992 Local Area Network Databook, pp. 1-288 ff | http://bitsavers.informatik.uni-stuttgart.de/components/national/_dataBooks/1992_National_Local_Area_Network_Databook.pdf |
| AN | National AN-746, *Software Driver Programmer's Guide for the DP83932 SONIC*, same book, pp. 1-396 to 1-425 | same file |
| T | *DP83934CVUL-20/25 MHz SONIC-T*, Rev. A (later relative with the same buffer management) | https://mm.digikey.com/Volume0/opasdata/d220001/medias/docus/1149/DP83934.pdf |
| T2 | *DP83936AVUL Full Duplex SONIC-T*, Rev. A | https://media.digikey.com/pdf/Data%20Sheets/Texas%20Instruments%20PDFs/DP83936AVUL.pdf |

"§" is a section of B unless a tag says otherwise. IEEE 802.3 (clauses 3.2.8
pad, 3.2.9 FCS) was used from general knowledge, no copy was fetched. The DP83932C data
sheet could not be downloaded. AN's appendix has National's sample driver; it
was read as evidence of how software uses the chip.

**[choice]** marks what the documents leave open, or where they disagree.

## Registers and commands

**R1 Register map.** B tables 4-1 to 4-3, pp. 1-312, 1-313; T figure 6-3 for
digits the scan leaves unclear (SR = 28h, RSC = 2Bh).
- 00 CR, 01 DCR, 02 RCR, 03 TCR, 04 IMR, 05 ISR, 06 UTDA, 07 CTDA, 08 TPS,
  09 TFC, 0A/0B TSA0/1, 0C TFS, 0D URDA, 0E CRDA, 0F/10 CRBA0/1, 11/12 RBWC0/1,
  13 EOBC, 14 URRA, 15 RSA, 16 REA, 17 RRP, 18 RWP, 19/1A TRBA0/1, 1B/1C TBWC0/1,
  1D/1E ADDR0/1, 1F LLFA, 20 TTDA, 21 CEP, 22/23/24 CAP2/1/0, 25 CE, 26 CDP,
  27 CDC, 28 SR, 29/2A WT0/1, 2B RSC, 2C CRCT, 2D FAET, 2E MPT, 2F MDT,
  30 to 3E factory test, 3F DCR2.
- DCR, DCR2 and CE can be written only in software reset (notes 2, 3).
- CAP2-0, SR, MDT are read only. The CAPs give "invalid data" outside reset;
  the model returns the cell anyway [choice].
- CRCT, FAET, MPT latch the inverse of what is written (note 4), so FFFFh clears
  them. TPS too (table 4-2 note 1).
- RSA, REA, RRP, RWP, CDP have no bit 0 (§4.3.9, 4.3.10). CEP has 4 bits, CDC 5.
- RCR status bits 8-0 and TCR status bits 10-0 are read only (figures 4-6, 4-7).
- Writes to TFS are shifted, in a direction not stated (table 4-2 note 2). Not
  modelled: users must not write there [choice].
- 30h to 3Eh read 0 and ignore writes [choice].

**R2 Hardware reset.** CR = 0094h (§4.3.1: bits 7, 4, 2). EOBC = 02F8h, RSC = 0,
IMR = 0, ISR = 0, CE = 0. DCR bits 15, 13 = 0; RCR RNT, BRD, LB1-0 = 0; DCR2 = 0.
- TCR: B says bits 8 and 1 are set, T says 8 and 0 with 1 clear. The model
  follows T, the later text; bit 1 would be a byte count mismatch [choice].
- Everything else is undefined on the chip; the model starts it at 0 [choice].

**R3 Command register.** §4.3.1.
- Writing 0 to a bit does nothing, except for RST.
- With RST set, one write clears it and *another* issues commands. The model
  ignores command bits in the write that clears RST. AN p. 1-405 step 9 can be
  read as doing both at once, but AN's code (p. 1-411) uses two writes [choice].
- Software reset clears bits 9, 8, 1, 0 and sets 7 and 2; registers keep their
  values. RXEN is also cleared: "the RXEN bit is reset when the receiver is
  disabled", though the reset paragraph calls bit 3 unaffected [choice].
- RXEN and RXDIS reset each other; so do ST and STP, and STP wins when both are
  written. RXDIS wins likewise [choice].
- Commands finish within the write, so LCAM, RRRA, TXP and HTX read back 0.
- The lock-up when LCAM and TXP are both set is not modelled [choice].

## Memory layout

**R4 Descriptor fields.** §3.2.3, §3.3, figures 3-3, 3-5, 3-12, 4-2.
- Address = upper register : 16-bit offset. The offset wraps inside its 64 KB
  page [choice: areas "must not cross" it, AN p. 1-405].
- 16-bit mode (DCR.DW = 0): fields are consecutive 16-bit words. 32-bit mode:
  one field per long word on D<15:0>, D<31:16> unused.
- Byte order is the BMODE pin (§1.3 p. 1-294, §5.3 p. 1-337; T §3.4), the
  owner's `little_endian` (true = BMODE 0). §1.3's figures give the lanes: big
  endian puts byte 0 on D<15:8> of a word and D<31:24> of a long word; little
  endian puts byte 0 on D<7:0> of both. A field is on D<15:0> in either data
  width (table 5-1 D31-D0, p. 1-335: 16-bit data on D15-D0), with D<31:16>
  unused in 32-bit mode (§3.4.1 p. 1-302, §3.4.3 p. 1-304, §3.5.1 p. 1-307,
  §4.1.1 p. 1-310). Hence:
  - big endian: a 16-bit mode field is high byte first; a 32-bit mode field is
    in bytes 2 and 3 of its long word, high byte first;
  - little endian: the field is in bytes 0 and 1 (of its word or long word), low
    byte first; in 32-bit mode bytes 2 and 3 are the unused half.
- The figures are drawn for the RBA and TBA only. That descriptor fields, being
  16-bit values on D<15:0>, take the same lanes is the model's reading [choice].
  (The big-endian figure labels byte 0 "LSB" and byte 1 "MSB", which conflicts
  with §1.4.1's "most significant byte first" for big endian; the model keeps
  the high byte first, as before.)
- "The SONIC may still write into" the unused half (§3.4.3). The model writes 0
  there in both byte orders [choice].
- Packet data are bytes in ascending addresses in both data widths and both byte
  orders: the byte ordering logic only steers byte n of the stream to the lane
  that the bus mode gives byte n (§1.4.1 p. 1-295, §1.4.2), and the owner's
  `dma` moves bytes in memory order. So do the FCS and FFh fill bytes (R23).
- `little_endian` is a pin: no reset or register changes it. It is checkpointed.

## CAM and address filter

**R5 Load CAM.** §4.1.1, §4.3.10. CDC descriptors at URRA:CDP, each entry number,
CAP0, CAP1, CAP2; then one field for CE. Afterwards CDP points past the CE field,
CDC = 0, LCAM clear, ISR.LCD set. With CDC = 0 only CE is read [choice].

**R6 Byte order in the CAM.** B p. 1-328: address 10:20:30:40:50:60, 10h first on
the wire, has CAP0 = 2010h, CAP1 = 4030h, CAP2 = 6050h. (T prints the example the
other way round; AN p. 1-403 agrees with B.) The CAP values are register
contents and do not depend on BMODE. In memory, a CAM descriptor field is a 16-bit
field (R4): little endian therefore stores the address in wire order (10h, 20h,
...), big endian with each pair of bytes swapped.

**R7 Filter.** §4.3.3, §2.2. A match with an enabled CAM entry accepts. BRD accepts
broadcast, PRO all physical addresses, AMC all multicast and broadcast.

**R8 Reject on CAM match** (DCR2.RJCM). §4.3.7. A match rejects, except a broadcast
that BRD (or AMC) accepts. No match accepts: taken from "will not invert the
function of BRD, PRO or AMC", i.e. the CAM's own function is inverted [choice].
The PCOMP pin and its PCM/PCNM bits have no effect.

## Receive resources and buffers

**R9 Resource descriptor.** §3.4.1, §3.4.4.2. Four fields: pointer low, high, word
count low, high; loaded into CRBA and RBWC. Pointer bits below the bus width are
ignored (AN p. 1-405). An odd count in 32-bit mode is rounded down [choice].

**R10 The ring.** RRP advances four fields and wraps from REA to RSA. After the
descriptor is read, RRP = RWP sets ISR.RBE, an early warning: the buffer just
read is still good (§3.4.7, §4.3.6). RWP may be REA (§3.4.4.2 note), so REA and RSA
compare equal. RRRA does the same read at any time.

**R11 End of a buffer.** §3.4.2.2, §3.4.6.1, p. 1-327. After a packet, RBWC < EOBC
means the buffer is used up: LPKT is set in that packet's status and the next
descriptor is read.
- T §6.3.3 says "less than or equal" for LPKT. That contradicts T's and B's own
  text elsewhere (equal: same buffer). "Less than" is used [choice].
- EOBC bit 0 counts as 0 in 32-bit mode (§3.4.4.4).
- The boundary must be *crossed*: a buffer that starts below EOBC is not
  replaced and ends in RBAE (§3.4.2.1 note). Modelled literally, with LPKT not
  set in that case [choice].

**R12 No more buffers.** §4.3.6 RBE notes 1-3, §3.4.7.
- If a buffer is used up while RBE is still set, reception stops.
- Clearing RBE then reads the descriptor at RRP, without comparing RRP and RWP:
  the text warns never to clear RBE before adding resources, and says the
  comparison follows the read. A comparison would also take a completely refilled
  ring for an empty one; the random test found that hang [choice].
- Clearing RBE while the last buffer is still in use only withdraws the warning.
  Note 3 taken alone would read a descriptor at once and lose the rest of the
  buffer [choice].
- A software reset ends this wait, so that RRRA starts afresh [choice].

**R13 Sequence numbers.** §3.4.3, p. 1-327. RSC = buffer number : packet number, both
modulo 256. The packet number counts up after each packet. A new buffer adds 1 to
the buffer number and clears the packet number, but not when read by RRRA.

## Transmit

**R14 Descriptor.** §3.5.1. Fields: status, config, packet size, fragment count,
then pointer low, pointer high, size per fragment, then link (bit 0 = EOL).
Fragments may have any alignment and any size from 1. A size of 0 adds nothing
[choice].

**R15 Sequence.** §3.5.3.1. TCR takes config bits 15-12. After the packet: status
written, HTX sampled, link read into CTDA. EOL = 1 ends with ISR.TXDN and TXP
clear; CTDA then holds the link with its EOL bit, and the next TXP goes on from
there with bit 0 ignored (§3.5.4, AN figure 1-5).

**R16 Status.** §3.5.1.2, §4.3.4. PTX for a good packet. Collision count, DEF, EXC,
OWC, EXD, FU are always 0: the modelled wire is free and memory is fast.
- PMB if the source address matches no enabled CAM entry (§2.3); never with CRCI.
- NCRS and CRSL are set in MAC loopback, otherwise clear.
- Config bits are not part of the status written.

**R17 Stops.** §3.5.3.2.
- Packet size different from the sum of the fragments: BCM, TXER, TXDN, and CTDA
  stays on the packet. Nothing goes on the wire: a real chip may emit a damaged
  start of the frame [choice]. An empty packet counts as a mismatch [choice].
- HTX: the packet under way is finished, TXDN set, CTDA stays on that packet.
- HTX when idle also gives TXDN ("the Halt Transmit command has been given")
  [choice].
- After 64 packets TXP stays set and later ticks go on, since a list without an
  end would never return. This is the model's own device [choice].

**R18 Appending.** §3.5.4: new descriptor, clear the old EOL, issue TXP again.

**R19 PINTR.** §4.3.4 bit 15 note. ISR.PINT is set when the config's PINTR is read
as 1 and TCR's was 0, so not for two such packets in a row.

**R20 FCS and padding.** The chip appends the FCS unless CRCI, and never pads
(§2.5, §2.6). `tx_out` carries no FCS: with CRCI the software's last four bytes
are checked and removed, and a frame whose FCS is wrong is not passed on, since
every station would drop it [choice].

**R21 Loopback.** §1.7, §4.3.3. LB1,0: 01 MAC, 10 ENDEC, 11 transceiver. The packet
goes through the normal filter into receive memory with LBK set. Only transceiver
loopback also reaches the network. In the other two modes the receiver does not
hear the network: `can_receive()` is false, `receive()` drops the frame [choice].

## Receive

**R22 Size and errors.** §3.4.6.2, §4.3.3. Under 64 bytes with the FCS is a runt,
taken only with RNT. A CRC error is taken only with ERR. A refused packet leaves
all pointers alone. PRX is set only without errors.
- Frames given to `receive()` under 60 bytes are padded with zeros, as an 802.3
  sender would have done, so runts arise only in loopback. Without this, short
  frames from a virtual network would all be dropped [choice].
- The data of a refused packet are not written to memory; the chip writes some of
  them past CRBA [choice].

**R23 Buffer contents.** §1.4.1, §3.4.3. Destination address to FCS, FCS included in
the byte count, filled with FFh to a whole word or long word. The next packet
follows directly. §1.4.1 also says the packet status "will be buffered to memory";
it is taken to mean the descriptor, because the buffer size examples (§3.4.4.4
note 1) leave no room for it in the buffer [choice].

**R24 Receive descriptor.** §3.4.3, §3.4.5, §3.4.6.1, §3.4.7. Fields: status (all of
RCR), byte count, pointer low, high, sequence number, link, in use.
- The first five are written, PKTRX set, link read. EOL = 0: CRDA = link and in
  use = 0. EOL = 1: RDE set, in use left alone.
- At the next accepted frame the same link is read again (from LLFA). Still EOL:
  frame lost, RDE set. Otherwise the held descriptor's in use is cleared and CRDA
  moves on. `can_receive()` looks at the link in the same way.
- in use is never read: no document says the chip looks at it.
- What CRDA holds at the end of a list is not clear. §4.3.9 and AN p. 1-402 say its
  bit 0 is the EOL bit, so the model keeps the link there, with bit 0 as the
  "internally stored EOL". Writing an even descriptor address to CRDA therefore
  starts a new list. §3.4.7 instead asks for the address of the *link field* in
  the new list; that literal use does not work here. AN's code (pp. 1-423, 1-424)
  writes the descriptor's address [choice].
- MC and BC are exclusive: §2.2 has physical, multicast and broadcast as three
  kinds [choice].
- CRS and COL are always 0. CRS is only said to show "network activity"
  [choice].

**R25 Buffer exceeded.** §3.4.7, §4.3.6. A packet larger than RBWC is written up to
the end of the buffer, RBAE is set, no descriptor is written, and the next
resource is read. It does not count as a missed packet [choice].

**R26 Tally counters.** §4.3.11. CRCT counts CRC errors in packets that pass the
address filter. MPT counts packets lost for want of descriptors or buffers, or
because the receiver is off. Wrapping to 0 sets ISR.CRC or ISR.MP. They stand still
in reset. FAET never counts: whole bytes have no alignment error. The FIFO never
overruns.

## Timer and interrupts

**R27 Timer.** §4.3.12, AN §2.2.6 and table 2-1. WT1:WT0 counts down every 200 ns.
ISR.TC is set on the step from 0 to FFFFFFFFh, N + 1 steps after loading N, and the
count goes on. Registers are as of the last `tick()`, so the owner should call it
before reading them or starting the timer.

**R28 Timer and reset.** "A hardware or software reset halts" the timer (§4.3.12),
but ST and STP are "unaffected" (§4.3.1). The model counts only while ST is set and
RST is clear, so it goes on after the reset [choice].

**R29 Interrupts.** §4.3.5, §4.3.6. The pin is active while ISR AND IMR is not 0. Writing
1 clears an ISR bit. Software reset affects neither register, nor, in the model,
the pin [choice]. BR, HBL and RFO are never set.

## Open points an integrator should look at

- **O1 Silicon revision (SR).** The documents say only that revisions count up from
  0000h (§4.3.13); T and T2 give 0101h and 0201h for their own parts. The model
  returns 0000h (`SILICON_REVISION` in sonic.cc). If a driver checks the value,
  a figure from a document or a real machine is needed.
- **O2** Command bits in the write that leaves reset (R3).
- **O3** CRDA at the end of a list (R24).
- **O4** Clearing RBE early (R12).
- **O5** `prom()` follows INTERFACE.md; no Apple document was consulted.
- Timing: no inter-frame gap, transmission time or bus latency is modelled.

## Exposure

A web search for Apple hardware notes returned a summary that mentioned, without
quoting code: that Linux's macsonic tells chip revisions 0004h and 0006h apart when it
sets the DMA width, has a PROM base address and a nibble table; that QEMU's Quadra 800
model uses a big-endian dp83932 with registers 4 bytes apart; and a forum report that the
PROM holds the address bit-reversed, followed by its inverse. None of the pages was
opened and none of this is used in the model; SR was left at 0000h for that reason.
The author is a language model, whose training data may have included such sources.
