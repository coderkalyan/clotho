// 7.8, 7.10.1: an element of a queue held in an entry can be overwritten in place.
module top;
  int a[string][$];
  initial begin
    a["k"].push_back(5);
    a["k"].push_back(6);
    $display("read %0d %0d", a["k"][0], a["k"][1]);
    a["k"][1] = 9;
    $display("written %0d %0d", a["k"][0], a["k"][1]);
    $display("size %0d num %0d", a["k"].size(), a.num());
  end
endmodule
