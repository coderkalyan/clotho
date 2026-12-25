// 7.8, 7.5.1: new[] on an element allocates and resizes that element alone.
module top;
  int d[string][];
  initial begin
    d["a"] = new[3];
    d["b"] = new[1];
    d["a"][2] = 7;
    d["a"] = new[5](d["a"]);
    $display("sizes %0d %0d", d["a"].size(), d["b"].size());
    $display("values %0d %0d", d["a"][2], d["a"][4]);
    $display("num %0d", d.num());
  end
endmodule
