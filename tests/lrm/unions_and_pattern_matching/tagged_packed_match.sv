module test;
  typedef union tagged packed {
    void None;
    bit [1:0] Narrow;
    bit [7:0] Wide;
  } u_t;
  u_t u;

  task show;
    case (u) matches
      tagged Wide .x       : $display("Wide %b", x);
      tagged Narrow 2'b01  : $display("Narrow is 01");
      tagged Narrow .x     : $display("Narrow %b", x);
      tagged None          : $display("None");
    endcase
  endtask

  initial begin
    u = tagged Wide 8'hff;
    show;
    u = tagged Narrow 2'b01;
    show;
    u = tagged Narrow 2'b10;
    show;
    u = tagged None;
    show;
  end
endmodule
