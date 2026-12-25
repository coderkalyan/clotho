// 7.10.5, 7.6: whatever kind of source is assigned to a bounded queue, the elements
// beyond the bound are discarded, with a warning.
module top;
  typedef int row_t[$];

  int b[$:2];
  int d[] = '{1, 2, 3, 4, 5};
  int a[5] = '{1, 2, 3, 4, 5};
  int q[$] = {0, 1, 2, 3, 4, 5, 6};

  function automatic row_t five();
    return {1, 2, 3, 4, 5};
  endfunction

  function automatic void extend(inout int f[$]);
    f = {f, 3, 4, 5};
  endfunction

  function void show(string tag);
    $write("%s %0d:", tag, b.size());
    for (int i = 0; i < b.size(); i++) $write(" %0d", b[i]);
    $write("\n");
    b = {};
  endfunction

  initial begin
    b = d;
    show("dynamic array");
    b = a;
    show("fixed array");
    b = q[1:5];
    show("slice");
    b = five();
    show("function");
    b = {1, 2};
    extend(b);
    show("inout");
  end
endmodule
