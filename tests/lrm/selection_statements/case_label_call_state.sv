// 12.5: items that are the same call are each evaluated, so a function that
// counts its calls gives each a new value, and again when the case statement is
// executed a second time. The search stops at the match.
module top;
  int count = 0;

  function automatic int tick();
    count++;
    return count;
  endfunction

  task run(int v);
    case (v)
      tick():  $display("%0d: first", v);
      tick():  $display("%0d: second", v);
      tick():  $display("%0d: third", v);
      default: $display("%0d: default", v);
    endcase
  endtask

  initial begin
    run(3);    // calls 1, 2 and 3
    run(5);    // calls 4 and 5
    $display("count=%0d", count);
  end
endmodule
