// unique_index of an associative array returns indices of its index type (7.12.1).
module top;
  int aa[string];
  string k[$];
  int ab, c;
  initial begin
    aa["a"] = 1;
    aa["b"] = 1;
    aa["c"] = 2;
    k = aa.unique_index();
    foreach (k[i]) begin
      if (k[i] == "a" || k[i] == "b") ab++;
      if (k[i] == "c") c++;
    end
    $display("size %0d", k.size());
    $display("a or b: %0d", ab);
    $display("c: %0d", c);
  end
endmodule
