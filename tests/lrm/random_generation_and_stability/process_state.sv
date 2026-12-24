// 18.13.4, 18.13.5: get_randstate returns the state at the time of the call,
// here in the middle of a sequence, without advancing the RNG, and
// set_randstate returns to that state each time.
module top;
  typedef bit [3:0][31:0] seq_t;
  process p;
  string  state;
  seq_t   undisturbed, a, b, c;

  function automatic seq_t draw();
    seq_t s;
    for (int i = 0; i < 4; i++) s[i] = $urandom;
    return s;
  endfunction

  initial begin
    p = process::self();
    p.srandom(5);
    repeat (3) void'($urandom);
    undisturbed = draw();
    p.srandom(5);
    repeat (3) void'($urandom);
    state = p.get_randstate();
    a = draw();
    p.set_randstate(state);
    b = draw();
    p.set_randstate(state);
    c = draw();
    $display("get does not advance: %b", a == undisturbed);
    $display("restored once: %b", a == b);
    $display("restored twice: %b", a == c);
  end
endmodule
