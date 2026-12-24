module top;
  int q [$];
  function automatic void walk(int path [$], int depth);
    path.push_back(depth);
    if (depth < 3)
      walk(path, depth + 1);
    $write("depth %0d:", depth);
    foreach (path[i])
      $write(" %0d", path[i]);
    $write("\n");
  endfunction
  initial begin
    walk(q, 1);
    $display("caller: %0d", q.size());
    $finish;
  end
endmodule
