// 18.14, 18.14.2: randsequence chooses its productions with the RNG of the
// calling thread.
module top;
  process     p;
  bit [127:0] v, a, b;

  task choose();
    for (int i = 0; i < 128; i++)
      randsequence (main)
        main : zero | one ;
        zero : { v[i] = 0; } ;
        one  : { v[i] = 1; } ;
      endsequence
  endtask

  initial begin
    p = process::self();
    p.srandom(5);
    choose();
    a = v;
    p.srandom(5);
    choose();
    b = v;
    p.srandom(6);
    choose();
    $display("same seed, same choices: %b", a == b);
    $display("another seed, other choices: %b", a != v);
  end
endmodule
