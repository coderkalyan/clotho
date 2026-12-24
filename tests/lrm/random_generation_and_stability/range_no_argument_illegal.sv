// 18.13.2: maxval has no default, so it cannot be omitted.
module top;
  int unsigned v;
  initial begin
    v = $urandom_range();
    $display("in range: %b", v <= 7);
  end
endmodule
