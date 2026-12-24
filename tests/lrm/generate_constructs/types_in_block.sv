// 27.2, 27.4: a typedef and a class in a loop block are distinct in each instance, narrow or wide.
module top;
  for (genvar i = 1; i < 200; i = i * 100) begin : g
    typedef logic [i:0] vec_t;
    class holder;
      static int n = i;
    endclass
    vec_t v = '1;
    initial #(i) $display("%0d %0d %0d", $bits(v), $countones(v), holder::n);
  end
endmodule
