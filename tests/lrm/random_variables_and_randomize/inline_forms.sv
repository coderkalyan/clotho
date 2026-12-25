// 18.7: the inline block can hold every constraint form a class can.
class C;
  bit sel;
  rand bit [7:0] a, b, c;
  rand bit [7:0] arr [3];
endclass

module top;
  C p = new;
  int ok;

  initial begin
    p.sel = 1;
    ok = p.randomize() with {
      solve a before b;
      sel -> { a == 1; }
      if (sel) b == 2; else b == 3;
      soft b == 3;
      c dist { 1 := 1, 2 := 1, 9 := 1 };
      unique { a, b, c };
      foreach (arr[i]) arr[i] == i + 4;
    };
    $display("ok=%0d a=%0d b=%0d c=%0d", ok, p.a, p.b, p.c);
    foreach (p.arr[i]) $display("arr[%0d]=%0d", i, p.arr[i]);
  end
endmodule
