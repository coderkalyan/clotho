// 11.4.14.1: an array operand streams its elements from its left bound, a queue from index 0,
// and each element whole, x and z bits included, whatever its width. A queue operand makes
// each stream here one of no fixed width.
module top;
  logic [64:0] wide [1:0];
  logic [2:0] narrow [0:8];
  logic [7:0] up [0:9];
  logic [7:0] down [9:0];
  logic [2:0] ring [$];
  byte none [$] = {};
  logic [7:0] bytes [$];
  logic [7:0] kept [];
  bit [7:0] flat [];
  logic [31:0] r;
  logic [23:0] part;
  logic [11:0] run;
  bit [1099:0] ones = '1;
  logic [7:0] late = 8'bx0z1_0101;
  logic [1107:0] long;
  byte len [1];
  byte body [$];
  byte letters [$] = '{8'h41, 8'h00, 8'h42, 8'h43, 8'h44, 8'h45, 8'h46, 8'h47, 8'h48, 8'h49};
  string text;

  initial begin
    wide[1] = {1'bz, 64'h0123_4567_89ab_cdef};
    wide[0] = {1'b1, 56'h00ff_00ff_00ff_00, 8'bxz10_01zx};
    bytes = {>>{wide, 6'b101101, none}};
    foreach (bytes[i]) $display("wide %0d %b", i, bytes[i]);

    foreach (narrow[i]) narrow[i] = i[2:0];
    narrow[4] = 3'bz1x;
    r = {>>{narrow, 5'b11111, none}};
    $display("narrow %b", r);

    foreach (up[i]) up[i] = 8'h10 + i[7:0];
    foreach (down[i]) down[i] = 8'h20 + i[7:0];
    up[3] = 8'bzzzz_xx01;
    part = {>>{up[2:4], none}};
    $display("slice %b", part);
    part = {>>{down[7:5], none}};
    $display("slice %h", part);

    // Twelve pushes and pops after the first eight move the queue's front several times over.
    for (int i = 0; i < 20; i++) begin
      ring.push_back(i[2:0]);
      if (ring.size() > 8) void'(ring.pop_front());
    end
    ring[2] = 3'bxz0;
    part = {>>{ring, none}};
    $display("queue %b", part);

    // 11.4.14.4, 7.4.5: a range past the end of that queue streams x for what
    // it does not have, and an unpack over a range writes only the elements it
    // names.
    run = {>>{ring with [6 +: 4], none}};
    $display("past the end %b", run);
    {>>{ring with [1 +: 3], none}} = 9'b111_000_1x1;
    part = {>>{ring, none}};
    $display("queue after %b", part);

    // 11.4.14: one 4-state operand makes the stream 4-state, however far into
    // it it comes.
    long = {>>{ones, late, none}};
    $display("long %b", long[15:0]);

    // 11.4.14.3, 11.4.14.4: a range reads the element of an array that the same re-ordered
    // stream has just unpacked.
    {<<8{len, body with [0 +: len[0]], none}} = 24'h221102;
    $display("counted %0d %0d %h %h", len[0], body.size(), body[0], body[1]);

    // 6.16: a zero byte is not part of a string.
    text = {>>{letters}};
    $display("text %0d %s", text.len(), text);

    kept = {>>{up}};
    flat = {>>{up}};
    $display("sizes %0d %0d", kept.size(), flat.size());
    foreach (kept[i]) $display("elem %0d %b %b", i, kept[i], flat[i]);
  end
endmodule
