// 18.4: the elements of a rand associative array are random; its size and
// index values are not.
class C;
  rand int a [int];
  constraint k { foreach (a[i]) a[i] == i + 100; }
endclass

module top;
  C p = new;
  int ok;

  initial begin
    p.a[-2] = 0;
    p.a[3] = 0;
    p.a[70] = 0;
    ok = p.randomize();
    $display("ok=%0d num=%0d", ok, p.a.num());
    $display("%0d %0d %0d", p.a[-2], p.a[3], p.a[70]);
  end
endmodule
