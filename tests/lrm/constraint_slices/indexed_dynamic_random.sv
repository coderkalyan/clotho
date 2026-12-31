// A reduction over an indexed slice of a random dynamic array constrains the elements that the
// state base selects at this call and no others (7.4.5, 18.5.7.2). and() == 15 holds only if
// every selected element is 15, and or() == 0 only if every one is 0.
module t;
  class C;
    rand bit [3:0] d[] = '{0, 0, 0, 0, 0, 0};
    int first, last;
    constraint ones { d[first +: 2].and() == 4'hF; }
    constraint zeros { d[last -: 2].or() == 0; }
  endclass

  C c;

  task automatic show(int first, int last);
    bit failed;
    bit not_15[6], not_0[6];
    c.first = first;
    c.last = last;
    repeat (100) begin
      if (c.randomize() != 1) failed = 1;
      foreach (not_15[i]) begin
        if (c.d[i] != 15) not_15[i] = 1;
        if (c.d[i] != 0) not_0[i] = 1;
      end
    end
    $write("failed %0d, always 15:", failed);
    foreach (not_15[i]) if (!not_15[i]) $write(" %0d", i);
    $write(", always 0:");
    foreach (not_0[i]) if (!not_0[i]) $write(" %0d", i);
    $write("\n");
  endtask

  initial begin
    c = new;
    show(0, 5);
    show(3, 2);
  end
endmodule
