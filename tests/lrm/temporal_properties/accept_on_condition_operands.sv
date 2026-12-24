// 16.12.14, 16.6: the condition of accept_on is any expression that an assertion
// allows, and a change of any part of it counts between ticks too.
class flags;
  static bit raised;
endclass

module top;
  typedef struct {
    bit valid;
    int value;
  } status_t;

  bit clk, start;
  bit [0:3] m = 4'b0010;
  int i;
  status_t status;
  bit x, y;
  bit [127:0] wide;
  real level;
  int f_index, f_member, f_static, f_xor, f_wide, f_real;

  // Only the abort keeps the operand, which never holds, from failing.
  assert property (@(posedge clk) start |-> accept_on (m[i]) ##2 1'b0) else f_index++;
  assert property (@(posedge clk) start |-> accept_on (status.valid) ##2 1'b0) else f_member++;
  assert property (@(posedge clk) start |-> accept_on (flags::raised) ##2 1'b0) else f_static++;
  assert property (@(posedge clk) start |-> accept_on (x ^ y) ##2 1'b0) else f_xor++;
  assert property (@(posedge clk) start |-> accept_on (wide) ##2 1'b0) else f_wide++;
  assert property (@(posedge clk) start |-> accept_on (level) ##2 1'b0) else f_real++;

  // One attempt of each. With pulse high, each condition is true once, between
  // the first tick and the second.
  task run(string what, bit pulse);
    f_index = 0;
    f_member = 0;
    f_static = 0;
    f_xor = 0;
    f_wide = 0;
    f_real = 0;
    start = 1;
    #5 clk = 1;
    #5 clk = 0;
    start = 0;
    if (pulse) begin
      #5 i = 2;
      #5 i = 0;
      #5 status.valid = 1;
      #5 status.valid = 0;
      #5 flags::raised = 1;
      #5 flags::raised = 0;
      #5 y = 0;
      #5 y = 1;
      #5 wide[100] = 1;
      #5 wide[100] = 0;
      #5 level = 0.25;
      #5 level = 0.0;
    end
    repeat (3) begin
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("%s, index of a select: fail=%0d", what, f_index);
    $display("%s, member of a structure: fail=%0d", what, f_member);
    $display("%s, static class property: fail=%0d", what, f_static);
    $display("%s, operand of an operator: fail=%0d", what, f_xor);
    $display("%s, bit 100 of a vector: fail=%0d", what, f_wide);
    $display("%s, real of 0.25: fail=%0d", what, f_real);
  endtask

  initial begin
    x = 1;
    y = 1;
    run("no abort", 1'b0);
    run("abort", 1'b1);
    $finish;
  end
endmodule
