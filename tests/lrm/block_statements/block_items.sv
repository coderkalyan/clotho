// Types and parameters can be declared in both kinds of block.
module m;
  initial begin
    typedef logic [3:0] nib_t;
    parameter int P = 3;
    localparam int Q = P * 2;
    nib_t n;
    n = Q;
    $display("n=%0d bits=%0d", n, $bits(n));
    fork
      typedef logic [7:0] oct_t;
      parameter int D = 2;
      localparam int E = D + 1;
      oct_t o;
      begin
        #E o = 9;
        $display("%0d: o=%0d bits=%0d", $time, o, $bits(o));
      end
    join
  end
endmodule
