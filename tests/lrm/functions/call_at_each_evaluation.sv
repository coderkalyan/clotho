// 13.4.2, 12.5, 20.6.2: a call in procedural code runs each time its expression is
// evaluated, though all its arguments (here none) are constant. Only $bits does
// not evaluate it. The comments give the value of each call.
module top;
  bit [7:0] v;

  function int tick();
    int n;
    n++;
    return n;
  endfunction

  initial begin
    v[tick()] = 1'b1;                            // 1
    v[tick()] = 1'b1;                            // 2
    $display("select written %b", v);
    $display("select read %b", v[tick()]);       // 3
    $display("argument %0d", $clog2(tick()));    // 4
    case (tick())                                // 5
      5: $display("case five");
      default: $display("case wrong");
    endcase
    case (8)
      tick(): $display("item first");            // 6
      tick(): $display("item second");           // 7
      tick(): $display("item third");            // 8
    endcase
    $display("bits %0d", $bits(tick()));
    $display("last %0d", tick());                // 9
  end
endmodule
