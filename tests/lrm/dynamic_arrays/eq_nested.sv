// 7.4.6, 11.4.5: nested arrays compare by the contents of their subarrays, and a
// subarray can be compared by itself. That the same values split differently are not
// equal rests on ruling D2.
module test;
  int a[][];
  int b[][];
  initial begin
    a = new[2];
    b = new[2];
    a[0] = new[1];
    b[0] = new[1];
    a[1] = new[2];
    b[1] = new[2];
    a[0][0] = 1;
    b[0][0] = 1;
    a[1][0] = 2;
    b[1][0] = 2;
    a[1][1] = 3;
    b[1][1] = 3;
    $display("same %b", a == b);
    b[1][1] = 6;
    $display("value %b, subarray %b", a == b, a[0] == b[0]);
    b[0] = new[2];
    b[0][0] = 1;
    b[0][1] = 2;
    b[1] = new[1];
    b[1][0] = 3;
    $display("split %b", a == b);
  end
endmodule
