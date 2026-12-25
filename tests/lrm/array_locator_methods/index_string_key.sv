// index is a string for an associative array with a string index (7.12.4).
module top;
  int aa[string];
  int r[$];
  initial begin
    aa["ant"] = 1;
    aa["cat"] = 3;
    r = aa.find(x) with (x.index > "b");
    $display("size %0d value %0d", r.size(), r[0]);
  end
endmodule
