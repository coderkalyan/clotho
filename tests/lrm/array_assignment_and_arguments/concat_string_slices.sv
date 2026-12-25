module top;
  string d [1:5];
  string s;
  string p [];
  initial begin
    d = '{"a", "b", "c", "d", "e"};
    s = "hel";
    p = {d[1:3], {s, "lo"}, d[4:5]};
    $display("size %0d", p.size());
    foreach (p[i])
      $display("p[%0d]=%s", i, p[i]);
    $finish;
  end
endmodule
