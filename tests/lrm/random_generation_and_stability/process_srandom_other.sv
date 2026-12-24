// 18.13.3, 9.7: srandom seeds the process it is called on, not the process that
// makes the call.
module top;
  typedef bit [3:0][31:0] seq_t;
  process p, other;
  seq_t   five, nine, drawn_by_other, drawn_by_caller;
  bit     go, done;

  function automatic seq_t draw();
    seq_t s;
    for (int i = 0; i < 4; i++) s[i] = $urandom;
    return s;
  endfunction

  initial begin
    other = process::self();
    wait (go);
    drawn_by_other = draw();
    done = 1;
  end

  initial begin
    p = process::self();
    p.srandom(5);
    five = draw();
    p.srandom(9);
    nine = draw();
    wait (other != null);
    p.srandom(9);
    other.srandom(5);
    drawn_by_caller = draw();
    go = 1;
    wait (done);
    $display("target has the new seed: %b", drawn_by_other == five);
    $display("caller keeps its own: %b", drawn_by_caller == nine);
  end
endmodule
