// 18.13.4, 18.13.5, 9.7: both state methods act on the process they are called
// on, so a state can be carried from one process to another.
module top;
  typedef bit [3:0][31:0] seq_t;
  process p, other;
  string  state;
  seq_t   mine, given, reread;
  bit     go, done;

  function automatic seq_t draw();
    seq_t s;
    for (int i = 0; i < 4; i++) s[i] = $urandom;
    return s;
  endfunction

  initial begin
    other = process::self();
    wait (go);
    given = draw();
    done = 1;
  end

  initial begin
    p = process::self();
    wait (other != null);
    state = p.get_randstate();
    mine = draw();
    other.set_randstate(state);
    state = other.get_randstate();
    go = 1;
    wait (done);
    p.set_randstate(state);
    reread = draw();
    $display("set on another process: %b", given == mine);
    $display("get from another process: %b", reread == mine);
  end
endmodule
