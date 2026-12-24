// 16.12: a property may be declared in a checker, and may use the checker's
// formal arguments.
checker limit_check(logic [3:0] v, limit, event clock);
  property below(x);
    x < limit;
  endproperty
  a1: assert property (@clock below(v))
    else $display("%0d is not below %0d", v, limit);
endchecker

module top;
  bit clk;
  logic [3:0] v;
  int t;

  bit [0:3][3:0] vs = 16'h3572;

  limit_check c0(v, 4'd4, posedge clk);

  initial begin
    for (t = 0; t < 4; t++) begin
      v = vs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("done");
  end
endmodule
