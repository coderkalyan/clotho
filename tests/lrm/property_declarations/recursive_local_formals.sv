// 16.12.17, Restriction 4: an expression of the formals may be bound to a local
// variable formal. Each level takes all its actuals from the level before.
module top;
  bit clk;
  logic go;
  int sig;
  int t;

  int sigs [20] = '{99, 0, 1, 1, 2, 3, 5, 8, 13, 99,
                    99, 0, 1, 1, 2, 3, 5, 9, 13, 99};

  property fibonacci1(local input int a, b, n, int fib_sig);
    (n > 0)
    |->
    (
      (fib_sig == a)
      and
      (1'b1 |=> fibonacci1(b, a + b, n - 1, fib_sig))
    );
  endproperty

  a1: assert property (@(posedge clk) go |=> fibonacci1(0, 1, 8, sig))
    else $display("failed at tick %0d", t);

  initial begin
    for (t = 0; t < 20; t++) begin
      go = t == 0 || t == 10;
      sig = sigs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("done");
  end
endmodule
