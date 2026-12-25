// %m combines the instance path with the generate blocks inside the module. A
// loop generate block is followed by the value of its genvar, which need not
// start at 0.
module leaf #(parameter int T = 0);
  for (genvar i = 2; i < 4; i++) begin : g
    initial #(T + i) $display("%m");
    if (i == 3) begin : inner
      function void f();
        $display("%m");
      endfunction
      initial #(T + 5) begin
        $display("%m");
        f();
      end
    end
  end
endmodule

module top;
  leaf #(0) a ();
  leaf #(10) b ();
endmodule
