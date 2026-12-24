// 6.19.3: arguments and results of the enumerated type pass without a cast, and an
// enumeration passes to an integer argument.
module top;
  typedef enum {red, green, blue} color_t;
  color_t c;
  task show(input color_t v);
    $display("input %0d", v);
  endtask
  task get(output color_t v);
    v = green;
  endtask
  task show_int(input int v);
    $display("int input %0d", v);
  endtask
  function color_t pick();
    return blue;
  endfunction
  initial begin
    show(blue);
    get(c);
    $display("output %0d", c);
    show_int(blue);
    c = pick();
    $display("result %0d", c);
  end
endmodule
