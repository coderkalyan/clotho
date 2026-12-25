// 12.4.2.2 with 12.4.2.1: a violation in a function belongs to the process that
// calls it, so it is discarded when that process resumes from an event control
// in another subroutine.
module top;
  logic a = 1, b = 1, y;
  event e;

  function automatic void overlap();
    unique if (a) y = 1;
    else if (b)   y = 0;
  endfunction

  task pause();
    @(e);
  endtask

  initial begin
    overlap();
    pause();
    $display("resumed");
  end

  initial #0 -> e;
endmodule
