// 12.4.2.1 and 12.5.3.1: always_comb, always_latch and always @ procedures each
// discard a pending report when they execute again in the same time step. After
// each #0 only b is 1, which violates nothing.
module top;
  logic a = 1, b = 0;
  logic y, z;

  always_comb begin
    z = 0;
    priority case (1'b1)
      a: z = 1;
      b: z = 0;
    endcase
  end

  always_latch
    unique if (a) y = 1;
    else if (b)   y = 0;

  always @(a or b)
    unique0 if (a) ;
    else if (b) ;

  initial begin
    #1 b = 1;    // overlap: unique, unique0
    #0 a = 0;
    #1 b = 0;    // no match: priority, unique
    #0 b = 1;
    #1 $display("done");
  end
endmodule
