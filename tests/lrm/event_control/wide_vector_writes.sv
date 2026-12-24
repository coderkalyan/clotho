// 9.4.2 with 11.5.1: a write to part of a wide vector is one event if it changes
// any bit, an edge only if it changes bit 0, and none if no bit changes.
// Each line gives the changes, posedges and negedges seen on each vector.
module top;
  logic [65535:0] v = '0;
  bit [65535:0] w = '0;
  integer i;
  int v_changes = 0, v_rises = 0, v_falls = 0;
  int w_changes = 0, w_rises = 0, w_falls = 0;

  always @(v) v_changes++;
  always @(posedge v) v_rises++;
  always @(negedge v) v_falls++;
  always @(w) w_changes++;
  always @(posedge w) w_rises++;
  always @(negedge w) w_falls++;

  task report(input string what);
    #1 $display("%s: logic %0d %0d %0d, bit %0d %0d %0d", what,
                v_changes, v_rises, v_falls, w_changes, w_rises, w_falls);
    v_changes = 0;
    v_rises = 0;
    v_falls = 0;
    w_changes = 0;
    w_rises = 0;
    w_falls = 0;
  endtask

  task write_bit(input integer index, input logic value);
    #1 i = index;
    v[i] = value;
    w[i] = value;
  endtask

  task write_byte(input integer index);
    #1 i = index;
    v[i +: 8] = 8'hff;
    w[i +: 8] = 8'hff;
  endtask

  task write_200(input integer index);
    #1 i = index;
    v[i +: 200] = '1;
    w[i +: 200] = '1;
  endtask

  initial begin
    write_bit(0, 1);
    report("bit 0, 0 to 1");
    write_bit(0, 1'bx);
    report("bit 0, 1 to x");
    write_bit(0, 1'bz);
    report("bit 0, x to z");
    write_bit(0, 1);
    report("bit 0, z to 1");
    write_bit(0, 1'bx);
    report("bit 0, 1 to x again");
    write_bit(0, 0);
    report("bit 0, x to 0");
    write_bit(40000, 1);
    report("far bit");
    write_bit(40000, 1);
    report("far bit, same value");
    write_bit(63, 1);
    report("bit 63");
    write_bit(64, 1);
    report("bit 64");
    write_bit(50000, 1'bx);
    report("far bit, 0 to x");
    write_bit(50000, 1'bz);
    report("far bit, x to z");
    write_byte(124);
    report("part across bit 128");
    write_200(1000);
    report("part of 200 bits");
    write_200(1000);
    report("part of 200 bits, same value");
    write_byte(65532);
    report("part over the top");
    write_byte(-4);
    report("part over the bottom");
    write_bit(65536, 1);
    report("bit above");
    write_bit(-1, 1);
    report("bit below");
    write_byte(65536);
    report("part above");
    write_byte(-8);
    report("part below");
    write_byte('x);
    report("part at x");
  end
endmodule
