// LRM 7.2, 7.10, 10.4.2: nonblocking assignments to two containers of different types in one
// struct variable.
module top;
  struct { string b [$]; int a [$]; } s;
  class C;
    int k;
  endclass
  struct { int q [$]; int aa [int]; C h [$]; } r;
  int aa [int] = '{7: 70, 9: 90};
  C h [$], c;
  int x [$] = '{1, 2};
  string y [$] = '{"a long enough string to be on the heap", "two"};

  initial begin
    s.a = '{5, 6, 7};
    s.b = '{"another string that is long enough for the heap"};
    repeat (2) begin
      s.b <= y;
      s.a <= x;
      #1 $display("%0d %0d %0d %0d %s|%s", s.a.size(), s.b.size(), s.a[0], s.a[1], s.b[0], s.b[1]);
    end

    // Of different kinds, and one of class handles.
    repeat (3) begin
      c = new;
      c.k = 5;
      h = '{null, c};
      r.h <= h;
      r.q <= x;
      r.aa <= aa;
      h.delete();
      c = null;
      #1 $display("%0d %0d %0d %0d %0d", r.q.size(), r.aa.num(), r.aa[7], r.aa[9], r.h[1].k);
    end
  end
endmodule
