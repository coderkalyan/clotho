// The legal counterpart of the illegal designs, with the declarations they need.
// A final procedure may be an empty block, call a void function, write a variable
// that an initial procedure writes, and read one that always_comb writes.
module top;
  bit clk = 0;
  int n = 0;
  event a, b;
  logic u = 1'b1;
  logic v;
  default clocking cb @(posedge clk); endclocking

  function void add();
    n = n + 1;
  endfunction

  always_comb v = u;

  initial ;
  initial begin
    n = 4;
    #1 $finish;
  end

  final begin end

  final begin
    add();
    n = n * 2;
    $display("n=%0d v=%b", n, v);
  end
endmodule
