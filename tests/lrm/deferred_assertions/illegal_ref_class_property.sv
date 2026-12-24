// 16.4: a non-static class property is a member of a dynamic variable; it cannot be passed
// by reference.
module top;
  class Box;
    int v = 1;
    static int s = 2;
  endclass
  Box box = new;
  int q [$] = '{3, 4};
  int f [2] = '{5, 6};
  int x = 7;
  function automatic void show(const ref int r); $display("int: %0d", r); endfunction
  function automatic void show_array(const ref int r [2]); $display("array: %0d %0d", r[0], r[1]); endfunction
  function automatic void show_queue(const ref int r [$]); $display("queue: %0d", r.size()); endfunction
  function automatic void show_box(const ref Box r); $display("box: %0d", r.v); endfunction
  function automatic void take(input int r); $display("input: %0d", r); endfunction
  function automatic void give(output int r); r = 1; endfunction
  function automatic void add(inout int r); r = r + 1; endfunction
  initial begin
    #1;
    a1: assert #0 (0) else show_array(f);
    f[1] = 60;
    #1;
    a2: assert #0 (0) else show(box.v);
    #1;
    a3: assert #0 (0) else show(x);
    #1;
    a4: assert #0 (0) else take(x);
    #1 $finish;
  end
endmodule
