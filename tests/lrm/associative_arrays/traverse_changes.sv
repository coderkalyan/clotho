// 7.9.4 to 7.9.7: traversal always sees the present entries, also after inserts and
// deletes and when the entry just visited is deleted.
module top;
  int a[int];
  int ix, status;
  function automatic void walk(string name);
    int i;
    $write("%s:", name);
    if (a.first(i))
      do $write(" %0d", i); while (a.next(i));
    $write(" back");
    if (a.last(i))
      do $write(" %0d", i); while (a.prev(i));
    $display;
  endfunction
  initial begin
    a[20] = 1;
    a[10] = 2;
    a[30] = 3;
    walk("start");
    a[25] = 4;
    a[5] = 5;
    a.delete(20);
    walk("changed");
    status = a.first(ix);
    a.delete(ix);
    status = a.next(ix);
    $display("after deleting the current entry %0d index %0d", status, ix);
  end
endmodule
