// 16.9.3: each $past call in an assertion has its own operand, tick count and
// gate. All calls here read the same variable, and two share an operand but
// not a gate.
module past_shared_variables;
  typedef struct packed {
    logic [3:0] a;
    logic [3:0] b;
  } s_t;

  bit clk = 0;
  s_t s = '{a: 4'd1, b: 4'd1};
  bit g = 0;

  // Values to compare with, set before each tick.
  logic [3:0] exp_a = 0, exp_b = 0, exp_sum = 0, exp_diff2 = 0, exp_gated = 0;

  bit pass, fail;

  assert property (@(posedge clk)
      $past(s.a) == exp_a && $past(s.b) == exp_b &&
      $past(s.a + s.b) == exp_sum && $past(s.a - s.b, 2) == exp_diff2 &&
      $past(s.a + s.b, , g) == exp_gated)
    pass = 1;
  else
    fail = 1;

  task tick(input int n, input logic [3:0] a, b, sum, diff2, gated);
    exp_a = a; exp_b = b; exp_sum = sum; exp_diff2 = diff2; exp_gated = gated;
    #5 clk = 1;
    #5 $display("tick %0d: pass=%b fail=%b", n, pass, fail);
    {pass, fail} = '0;
    clk = 0;
  endtask

  initial begin
    //                                     a  b  a+b  a-b(2)  a+b(gated)
    s = '{a: 4'd5, b: 4'd2}; g = 1; tick(1, 1, 1, 2,  0, 2);  // all defaults
    s = '{a: 4'd9, b: 4'd4}; g = 0; tick(2, 5, 2, 7,  0, 7);
    s = '{a: 4'd8, b: 4'd1}; g = 1; tick(3, 9, 4, 13, 3, 7);
    s = '{a: 4'd6, b: 4'd5}; g = 0; tick(4, 8, 1, 9,  5, 9);
                                    tick(5, 6, 5, 11, 7, 9);
    // The past sum is 11, so comparing it with 10 fails.
                                    tick(6, 6, 5, 10, 1, 9);
  end
endmodule
