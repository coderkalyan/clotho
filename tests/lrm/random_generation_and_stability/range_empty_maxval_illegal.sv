// 18.13.2: maxval has no default, so its place cannot be left empty.
module top;
  int unsigned v;
  initial begin
    v = $urandom_range(, 3);
    $display("in range: %b", v <= 7);
  end
endmodule
