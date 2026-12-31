// A weight can be a random variable that has a dist itself. The weights of x are those for the value
// that w gets in the same call, in whatever order the two are declared (18.5.3, 18.3).
module t;
  class WeightLast;
    rand bit x;
    rand bit [1:0] w;
    constraint a { x dist {0 := w, 1 := 1}; }
    constraint b { w dist {1 := 1, 3 := 3}; }
  endclass

  class WeightFirst;
    rand bit [1:0] w;
    rand bit x;
    constraint a { w dist {1 := 1, 3 := 3}; }
    constraint b { x dist {0 := w, 1 := 1}; }
  endclass

  WeightLast l;
  WeightFirst f;
  int l_count[4][2], f_count[4][2];
  bit failed;

  // By the Hoeffding bound the share of n in total calls is this far from num/den with probability
  // below 5e-9. The result is 0 if total is 0.
  function automatic bit share(int n, int total, int num, int den);
    int d = n * den - total * num;
    return d * d < 10 * total * den * den;
  endfunction

  function automatic void check(string name, int n1_0, int n1_1, int n3_0, int n3_1);
    if (n1_0 + n1_1 + n3_0 + n3_1 == 4000
        && share(n1_0, n1_0 + n1_1, 1, 2) && share(n3_0, n3_0 + n3_1, 3, 4))
      $display("%s: ok", name);
    else $display("%s: wrong", name);
  endfunction

  // How often w is 1 is not checked. If x had the weights for the value from before the call, its
  // shares would be the same for both values of w.
  initial begin
    l = new;
    f = new;
    repeat (4000) begin
      if (l.randomize() != 1) failed = 1;
      l_count[l.w][l.x]++;
      if (f.randomize() != 1) failed = 1;
      f_count[f.w][f.x]++;
    end
    if (failed) $display("a call failed");
    check("w declared last", l_count[1][0], l_count[1][1], l_count[3][0], l_count[3][1]);
    check("w declared first", f_count[1][0], f_count[1][1], f_count[3][0], f_count[3][1]);
  end
endmodule
