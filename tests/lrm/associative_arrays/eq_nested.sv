// 7.4.6, 11.4.5: equality compares the contents of elements that are queues.
module top;
  int a[string][$], b[string][$];
  initial begin
    a["k"] = {1, 2};
    b["k"] = {1, 2};
    $display("same %0d", a == b);
    b["k"].push_back(3);
    $display("longer %0d", a == b);
  end
endmodule
