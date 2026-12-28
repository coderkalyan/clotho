// 7.6, 10.10: a concatenation with another number of elements than its fixed-size array assigns
// nothing. A variable or temporary that is new in this execution of the statement then holds its
// type's default (6.21), whatever an earlier execution of it left in the same place.
module top;
  typedef int a2 [2];
  typedef struct { int v [2]; int k; } st;
  typedef struct { int v [2]; string s; } named;
  int q [$];
  int same [2] = '{7, 8}, other [2] = '{3, 4};
  int x [2], n;
  st t = '{'{7, 8}, 5};
  st u;
  logic unknown = 1'bx;

  function automatic a2 ret(bit c);
    return c ? {q} : other;
  endfunction

  initial begin
    for (int i = 0; i < 3; i++) begin
      if (i == 1) q = '{1, 2, 3};
      else q = '{7, 8};
      begin
        // Declaration initializers. The arm that is a concatenation can be either one, and
        // only the arm that is taken counts.
        automatic a2 whole = {q};
        automatic st member = '{v: {q}, k: 5};
        automatic a2 first = i >= 0 ? {q} : other;
        automatic a2 second = i < 0 ? other : {q};
        automatic a2 taken = i == 1 ? {q} : other;
        automatic a2 nested = i < 0 ? other : i == 0 ? other : {q};
        // 11.4.11: an unknown condition combines the two arms.
        automatic a2 merged = unknown ? {q} : same;
        $display("%p %p", whole, member);
        $display("%p %p %p %p %p", first, second, taken, nested, merged);
      end
      $display("%p %p", ret(1), ret(0));
      $display("%0d %0d", t == st'{v: {q}, k: 5}, $bits(named'{{q}, "abc"}));
      // 11.3.6: the value of an assignment to a pattern is not written on either.
      u = '{'{4, 4}, 4};
      u = (st'{x, n} = st'{v: {q}, k: i});
      $display("%p %p %0d", u, x, n);
    end
  end
endmodule
