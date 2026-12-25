// 7.9.9: assignment copies entries, so later changes to either array, including
// changes inside a queue element, do not reach the other.
module top;
  int a[string][$], b[string][$];
  initial begin
    a["k"] = {1, 2};
    b = a;
    b["k"].push_back(3);
    b["n"] = {9};
    $display("source num %0d size %0d", a.num(), a["k"].size());
    a["k"][0] = 7;
    $display("target num %0d size %0d first %0d", b.num(), b["k"].size(), b["k"][0]);
  end
endmodule
