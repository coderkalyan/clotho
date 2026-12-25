// 13.5.2, 7.9.9: deleting a referenced element, or assigning the whole array, outdates
// the reference. The subroutine can still use it, but its changes no longer reach
// the array.
module top;
  int a[int], b[int];
  function automatic void remove(ref int r);
    a.delete(1);
    r = 99;
    $display("delete: r %0d exists %0d", r, a.exists(1));
    a[1] = 5;
    r = 77;
    $display("new entry: r %0d a[1] %0d", r, a[1]);
  endfunction
  function automatic void replace(ref int r);
    a = b;
    r = 9;
    $display("assignment: r %0d a[1] %0d", r, a[1]);
  endfunction
  initial begin
    a[1] = 3;
    b[1] = 2;
    remove(a[1]);
    replace(a[1]);
  end
endmodule
