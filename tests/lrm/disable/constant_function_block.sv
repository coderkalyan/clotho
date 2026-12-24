// disable of a local block works in a constant function call, evaluated at
// elaboration (9.6.2, 13.4.3). 20 is halved four times before it reaches 1.
module top;
  function int log2(input int v);
    log2 = 0;
    begin : scan
      forever begin
        if (v <= 1)
          disable scan;
        v = v >> 1;
        log2 = log2 + 1;
      end
    end
  endfunction

  localparam int W = log2(20);

  initial
    $display("W=%0d", W);
endmodule
