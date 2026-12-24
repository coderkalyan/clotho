module top;
  int a [2][string];
  initial begin
    a[1]["k"] = 3;
    $display("%0d %0d", a[0].num(), a[1].num());
    $display("%0d", a[1]["k"]);
  end
endmodule
