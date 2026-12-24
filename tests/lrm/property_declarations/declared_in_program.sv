// 16.12: a property may be declared in a program.
module top;
  bit clk;
  logic [3:0] v;
  int t;

  bit [0:3][3:0] vs = 16'h3572;

  program checks;
    property below(x);
      x < 4;
    endproperty
    a1: assert property (@(posedge clk) below(v))
      else $display("failed at tick %0d", t);
  endprogram

  initial begin
    for (t = 0; t < 4; t++) begin
      v = vs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("done");
  end
endmodule
