// 10.6: a procedural assign and a force are treated just as a continuous assignment.
// So they too react to a variable read only inside the function they call, or inside
// a function called by that one. This is a ruling, as in continuous_assign_reads.
module top;
  int arg = 1;
  int other = 2;
  int a1, a2;
  int f1, f2;
  wire [31:0] w;

  function automatic int direct(int a);
    return a * 10 + other;
  endfunction

  function automatic int nested(int a);
    return direct(a) + 1000;
  endfunction

  initial begin
    assign a1 = direct(arg);
    assign a2 = nested(arg);
    force f1 = direct(arg);
    force f2 = nested(arg);
    force w = direct(arg);
    #1;
    $display("start: assign %0d", a1);
    $display("start: assign nested %0d", a2);
    $display("start: force %0d", f1);
    $display("start: force nested %0d", f2);
    $display("start: force net %0d", w);
    other = 3;
    #1;
    $display("other changed: assign %0d", a1);
    $display("other changed: assign nested %0d", a2);
    $display("other changed: force %0d", f1);
    $display("other changed: force nested %0d", f2);
    $display("other changed: force net %0d", w);
    arg = 4;
    #1;
    $display("argument changed: assign %0d", a1);
    $display("argument changed: assign nested %0d", a2);
    $display("argument changed: force %0d", f1);
    $display("argument changed: force nested %0d", f2);
    $display("argument changed: force net %0d", w);
  end
endmodule
