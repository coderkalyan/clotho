// 16.12.17, 16.8.2 by 16.12.19: each attempt has its own copy of the local
// formals at every level. The beats of requests 1 and 2 are interleaved; the
// second beat of request 1, at tick 6, carries the third byte wrong.
module top;
  bit clk;
  bit rst = 0;
  logic req, valid, last;
  logic [1:0] req_id, tag;
  logic [31:0] model;
  logic [7:0] data;
  int t;
  bit [0:6] fail;

  bit [0:6]       reqs    = 7'b1100000;
  bit [0:6][1:0]  req_ids = 14'b01_10_00_00_00_00_00;
  bit [0:6][31:0] models  = {32'h44332211, 32'h88776655, 160'h0};
  bit [0:6]       valids  = 7'b0011111;
  bit [0:6][1:0]  tags    = 14'b00_00_01_10_10_01_01;
  bit [0:6][7:0]  datas   = 56'h00_00_11_55_66_22_34;
  bit [0:6]       lasts   = 7'b0000100;

  property beat(local input logic [31:0] exp,
                local input logic [1:0] id,
                local input int i);
    (valid && tag == id)[->1]
    |->
    (
      (data == exp[i*8+:8])
      and
      (if (!last) (1'b1 |=> beat(exp, id, i + 1)))
    );
  endproperty

  property write_ok;
    logic [31:0] exp;
    logic [1:0] id;
    disable iff (rst)
      (req, exp = model, id = req_id) |=> beat(exp, id, 0);
  endproperty

  a1: assert property (@(posedge clk) write_ok) else fail[t] = 1;

  initial begin
    for (t = 0; t < 7; t++) begin
      req = reqs[t];
      req_id = req_ids[t];
      model = models[t];
      valid = valids[t];
      tag = tags[t];
      data = datas[t];
      last = lasts[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("fail %b", fail);
  end
endmodule
