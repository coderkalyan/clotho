// A queue supports the slices that a fixed array does, such as q[p +: 2] and q[p -: 2]
// (7.10.1, 7.4.5). After +: or -: comes a number of elements, where q[a:b] has an index.
module t;
  class C;
    rand bit [3:0] q[$] = {0, 0, 0, 0, 0, 0};
    int first, last;
    constraint ones { q[first +: 2].and() == 4'hF; }
    constraint zeros { q[last -: 2].or() == 0; }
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
        if (c.q[i] != 15) not_15[i] = 1;
        if (c.q[i] != 0) not_0[i] = 1;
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
