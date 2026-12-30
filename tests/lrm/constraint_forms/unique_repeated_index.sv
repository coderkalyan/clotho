// The values of the indexes at each call decide whether two elements are the same member. If
// they are, the group has no effect. 18.5.4 does not mention repetition, so this is a ruling on
// its "group of variables".
module t;
  class C;
    rand bit a[2];
    int i, j;
    constraint u { unique {a[i], a[j]}; }
  endclass

  C c;

  function automatic void show(int i, int j);
    bit failed = 0;
    bit equal = 0;
    c.i = i;
    c.j = j;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a[0] == c.a[1]) equal = 1;
    end
    $display("i=%0d j=%0d failed: %0d, a[0] can equal a[1]: %0d", i, j, failed, equal);
  endfunction

  initial begin
    c = new;
    show(0, 0);
    show(0, 1);
    show(1, 1);
  end
endmodule
