// 7.5: associative array elements start empty and are separate.
module test;
  int d[][string];
  initial begin
    d = new[2];
    d[0]["a"] = 1;
    d[1]["b"] = 2;
    $display("%0d %0d", d[0].num(), d[1].num());
    $display("%0d %0d", d[1].exists("a"), d[1]["b"]);
  end
endmodule
