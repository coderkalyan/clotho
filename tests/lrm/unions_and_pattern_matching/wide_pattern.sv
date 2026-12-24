module test;
  typedef union tagged packed { void None; bit [199:0] Wide; } u_t;
  localparam bit [199:0] LOW = 200'h5;
  localparam bit [199:0] HIGH = LOW | (200'h1 << 150);
  u_t v;

  task show;
    case (v) matches
      tagged Wide LOW  : $display("LOW");
      tagged Wide HIGH : $display("HIGH");
      default          : $display("default");
    endcase
    if (v matches tagged Wide .x) $display("bit 150 %b low %h", x[150], x[3:0]);
  endtask

  initial begin
    v = tagged Wide HIGH;
    show;
    v = tagged Wide LOW;
    show;
  end
endmodule
