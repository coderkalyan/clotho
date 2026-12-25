module test;
  typedef union tagged packed { void None; bit [7:0] Narrow; bit [15:0] Wide; } u_t;

  function automatic u_t make(bit [7:0] x);
    return tagged Narrow x;
  endfunction

  function automatic int next_of(u_t v);
    if (v matches tagged Narrow .x) return x + 1;
    return 0;
  endfunction

  localparam u_t P = make(8'hab);
  localparam int N = next_of(make(8'd20));

  initial begin
    if (P matches tagged Narrow .x) $display("P %h", x);
    else $display("P not Narrow");
    $display("N %0d", N);
  end
endmodule
