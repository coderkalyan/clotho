// 25.7.1: a task of the interface blocks its caller while another module answers it.
interface simple_bus(input logic clk);
  logic req = 0;
  logic gnt = 0;
  logic [7:0] addr;
  logic [7:0] data;
  task read(input logic [7:0] raddr, output logic [7:0] rdata);
    @(negedge clk);
    addr = raddr;
    req = 1;
    @(posedge gnt);
    rdata = data;
    req = 0;
    @(negedge gnt);
  endtask
endinterface

module mem(simple_bus a);
  always @(posedge a.clk)
    if (a.req) begin
      a.data = ~a.addr;
      a.gnt = 1;
    end
    else a.gnt = 0;
endmodule

module cpu(simple_bus b);
  logic [7:0] d;
  initial begin
    #1 b.read(8'h12, d);
    $display("%h at %0d", d, $time);
    b.read(8'ha0, d);
    $display("%h at %0d", d, $time);
  end
endmodule

module top;
  logic clk = 0;
  simple_bus i(clk);
  mem m(.a(i));
  cpu c(.b(i));
  initial repeat (20) #5 clk = ~clk;
endmodule
