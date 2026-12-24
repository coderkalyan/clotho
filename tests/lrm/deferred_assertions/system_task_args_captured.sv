// 16.4: arguments passed by value are evaluated together with the assertion expression.
module top;
  int x;
  initial begin
    #1 x = 1;
    a1: assert #0 (0) else $display("observed: x=%0d", x);
    x = 2;
    #1 x = 3;
    a2: assert final (0) else $display("final: x=%0d", x);
    x = 4;
    #1 $finish;
  end
endmodule
