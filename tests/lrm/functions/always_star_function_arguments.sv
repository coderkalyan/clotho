// 9.2.2.2.2: always @* is sensitive only to the arguments of a function it calls,
// while always_comb is also sensitive to the variables read within the function
// (9.2.2.2.1). The LRM says both expressly.
module top;
  int arg = 1;
  int other = 2;
  int star, comb;

  function automatic int f(int a);
    return a * 10 + other;
  endfunction

  always @* star = f(arg);

  always_comb comb = f(arg);

  initial begin
    #1 arg = 2;
    #1;
    $display("argument changed: always @* %0d", star);
    $display("argument changed: always_comb %0d", comb);
    other = 3;
    #1;
    $display("other changed: always @* %0d", star);
    $display("other changed: always_comb %0d", comb);
    arg = 4;
    #1;
    $display("argument changed again: always @* %0d", star);
    $display("argument changed again: always_comb %0d", comb);
  end
endmodule
