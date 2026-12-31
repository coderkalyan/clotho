// A slice that reaches outside a fixed or dynamic array is an evaluation error even if the with
// expression reads no element (18.5.12, ruling), for state and for random elements. The call
// returns 0 and leaves n as it was (18.6.3). Inside the array the sum is the constant width, 2.
module t;
  class C;
    rand int n;
    int state_fixed[4] = '{1, 2, 4, 8};
    int state_dynamic[] = '{1, 2, 4, 8};
    rand int random_fixed[4];
    rand int random_dynamic[] = '{1, 2, 4, 8};
    int kind, p;
    constraint c {
      if (kind == 0) n == state_fixed[p +: 2].sum() with (1);
      if (kind == 1) n == state_dynamic[p +: 2].sum() with (1);
      if (kind == 2) n == random_fixed[p +: 2].sum() with (1);
      if (kind == 3) n == random_dynamic[p +: 2].sum() with (1);
    }
  endclass

  C c;

  task automatic show(int p);
    int ret;
    c.p = p;
    $write("[%0d +: 2]", p);
    for (int kind = 0; kind < 4; kind++) begin
      c.kind = kind;
      c.n = 7;
      ret = c.randomize();
      $write(" returned %0d: %0d%s", ret, c.n, kind < 3 ? "," : "\n");
    end
  endtask

  initial begin
    c = new;
    show(3);
    show(-1);
    show(2);
  end
endmodule
