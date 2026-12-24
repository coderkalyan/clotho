// 18.14.1: a thread added at the end of a block leaves the random numbers of
// the threads before it as they were.
module top;
  typedef bit [3:0][31:0] seq_t;
  process p;
  seq_t   alone, first, added;

  function automatic seq_t draw();
    seq_t s;
    for (int i = 0; i < 4; i++) s[i] = $urandom;
    return s;
  endfunction

  initial begin
    p = process::self();
    p.srandom(5);
    fork
      alone = draw();
    join
    p.srandom(5);
    fork
      first = draw();
      added = draw();
    join
    $display("first thread unchanged: %b", alone == first);
  end
endmodule
