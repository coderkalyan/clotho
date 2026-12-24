// 11.4.13: the members given by an associative array are its elements, not its indices.
module top;
  int aa [int];
  int a;
  initial begin
    aa[100] = 7;
    aa[200] = 8;
    a = 8;
    $display("element %b", a inside {aa});
    a = 100;
    $display("index %b", a inside {aa});
  end
endmodule
