module top;
  int d [];
  task automatic show(input int s [3]);
    $display("input: %0d %0d %0d", s[0], s[1], s[2]);
  endtask
  task automatic three(output int o [3]);
    o = '{17, 18, 19};
  endtask
  initial begin
    d = '{1, 2, 3, 4, 5, 6};
    show(d[1:3]);
    three(d[2:4]);
    $write("output %0d:", d.size());
    foreach (d[i])
      $write(" %0d", d[i]);
    $write("\n");
    $finish;
  end
endmodule
