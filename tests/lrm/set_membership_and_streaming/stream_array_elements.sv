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

    kept = {>>{up}};
    flat = {>>{up}};
    $display("sizes %0d %0d", kept.size(), flat.size());
    foreach (kept[i]) $display("elem %0d %b %b", i, kept[i], flat[i]);
  end
endmodule
