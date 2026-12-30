// 6.24.1, 7.6: a cast of a queue or dynamic array to a fixed-size array of equivalent elements
// gives what a variable of that type holds after the assignment, which is the elements from the
// left, also where they hold strings or queues.
module top;
  typedef struct { string s; int i; } rec;
  typedef rec recs [$];
  typedef rec two_recs [2];
  typedef int iq [$];
  typedef iq queues [$];
  typedef iq two_queues [2];
  typedef string strings [$];
  typedef string two_strings [2];
  typedef string down [1:0];
  typedef struct { two_strings n; int k; } named;

  recs eq = '{'{"ab", 1}, '{"c", 2}};
  queues qq = '{'{1, 2}, '{3}};
  string d [] = '{"x", "yz"};
  strings sq = '{"a", "bb"}, r;
  two_recs e;
  two_queues f;
  two_strings s, nb, w;
  down dn;
  named x;

  assign w = two_strings'(sq);
  function automatic two_strings ret();
    return two_strings'(sq);
  endfunction
  function automatic void show(two_strings a);
    $display("%p", a);
  endfunction

  initial begin
    e = two_recs'(eq);
    $display("%p", e);
    f = two_queues'(qq);
    $display("%p", f);
    s = two_strings'(d);
    dn = down'(d);
    $display("%p %s %s", s, dn[1], dn[0]);
    show(two_strings'(d));
    $display("%0d", two_strings'(d) == s);
    x = '{two_strings'(sq), 3};
    $display("%p", x);
    r = {two_strings'(sq), "z"};
    $display("%p", r);
    #1 $display("%p %p", w, ret());
    nb <= two_strings'(sq);
    #1 $display("%p", nb);
    nb = #1 two_strings'(d);
    $display("%p", nb);
    // The array holds its own elements.
    s = two_strings'(sq);
    sq[0] = "changed";
    $display("%p", s);
  end
endmodule
