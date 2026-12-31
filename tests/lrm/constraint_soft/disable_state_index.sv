// The index in disable soft can be a state variable. Its value at each call selects the element
// (18.5.13.2, 18.4).
module t;
  class C;
    rand bit [1:0] a[3];
    int k;
    constraint c { foreach (a[i]) soft a[i] == 1; disable soft a[k]; }
  endclass

  C c;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  function automatic void check(string what, int k);
    bit ok = 1;
    bit [3:0] seen = 0;
    c.k = k;
    repeat (500) begin
      if (c.randomize() != 1) ok = 0;
      foreach (c.a[i]) begin
        if (i == k) seen[c.a[i]] = 1;
        else if (c.a[i] != 1) ok = 0;
      end
    end
    verdict(what, ok && seen == 4'b1111);
  endfunction

  initial begin
    c = new;
    check("index 0", 0);
    check("index 2", 2);
  end
endmodule
