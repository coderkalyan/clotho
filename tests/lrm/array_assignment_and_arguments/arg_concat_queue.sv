module top;
  int x;
  int y;
  int d [];
  function automatic void show(string name, int a [$]);
    $write("%s %0d:", name, a.size());
    foreach (a[i])
      $write(" %0d", a[i]);
    $write("\n");
  endfunction
  initial begin
    x = 5;
    y = 6;
    d = '{7, 8};
    show("elements", {x, y});
    show("arrays", {d, x, d});
    show("empty", {});
    $finish;
  end
endmodule
