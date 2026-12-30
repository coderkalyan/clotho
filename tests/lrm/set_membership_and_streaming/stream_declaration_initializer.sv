// 11.4.14: a stream can initialize a variable in its declaration, in a module, a class and a function.
module top;
  localparam logic [23:0] V = 24'h112233;
  localparam logic [15:0] W = 16'h4455;
  byte q [$] = {<<8{V}};
  class C;
    byte m [2] = {<<8{W}};
  endclass
  C o;
  function automatic void show(logic [23:0] x);
    byte b [$] = {>>{x}};
    $write("function %0d:", b.size());
    foreach (b[i]) $write(" %h", b[i]);
    $write("\n");
  endfunction
  initial begin
    $write("module %0d:", q.size());
    foreach (q[i]) $write(" %h", q[i]);
    $write("\n");
    o = new;
    $display("class %h %h", o.m[0], o.m[1]);
    show(V);
  end
endmodule
