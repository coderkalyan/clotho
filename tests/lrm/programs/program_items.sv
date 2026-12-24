// 24.3: a program may contain type, data and net declarations, classes,
// subroutines, continuous assignments, and initial and final procedures.
module top;
endmodule

program p;
  typedef logic [7:0] byte_t;
  localparam byte_t STEP = 2;
  class Counter;
    int n;
    function new(int start);
      n = start;
    endfunction
    function int bump();
      n++;
      return n;
    endfunction
  endclass
  byte_t a = 4;
  wire [7:0] b;
  Counter c;
  assign b = a + STEP;
  function int twice(int x);
    return 2 * x;
  endfunction
  task show(string what, int x);
    $display("%s %0d", what, x);
  endtask
  initial begin
    c = new(10);
    #1 show("net", b);
    show("class", c.bump());
    show("function", twice(21));
  end
  final $display("final %0d", a);
endprogram : p
