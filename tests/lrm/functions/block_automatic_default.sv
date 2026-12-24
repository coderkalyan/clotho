// 6.21, 6.8, 7.5, 7.10: automatic variables without an initializer return to the
// default value of their type on each entry to the block.
class C;
endclass

module top;
  typedef struct { int i; real r; } pair_t;

  initial
    for (int i = 0; i < 2; i++) begin
      automatic logic [3:0] l;
      automatic pair_t p;
      automatic string s;
      automatic int q[$];
      automatic C h;
      automatic int arr[2];
      automatic int d[];
      automatic int a[string];
      $display("pass %0d logic %b", i, l);
      $display("pass %0d struct %0d %.1f", i, p.i, p.r);
      $display("pass %0d string [%s]", i, s);
      $display("pass %0d queue %0d", i, q.size());
      $display("pass %0d handle null %0d", i, h == null);
      $display("pass %0d array %0d", i, arr[1]);
      $display("pass %0d dynamic array %0d", i, d.size());
      $display("pass %0d associative array %0d", i, a.num());
      l = 4'd1;
      p.i = 2;
      p.r = 3.5;
      s = "old";
      q.push_back(4);
      h = new();
      arr[1] = 5;
      d = new[3];
      a["key"] = 6;
    end
endmodule
