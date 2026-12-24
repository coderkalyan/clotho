// 18.14, 18.14.2: randcase chooses its branches with the RNG of the calling
// thread.
module top;
  process     p;
  bit [127:0] a, b, c;

  function automatic bit [127:0] choices();
    bit [127:0] v;
    for (int i = 0; i < 128; i++)
      randcase
        1: v[i] = 0;
        1: v[i] = 1;
      endcase
    return v;
  endfunction

  initial begin
    p = process::self();
    p.srandom(5);
    a = choices();
    p.srandom(5);
    b = choices();
    p.srandom(6);
    c = choices();
    $display("same seed, same choices: %b", a == b);
    $display("another seed, other choices: %b", a != c);
  end
endmodule
