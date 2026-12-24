// 18.12: outside a class, randomize without std:: is the scope randomize
// function, on variables of the module and of the function alike.
module top;
  bit [15:0] addr;
  bit [31:0] data;

  function bit gen_stim();
    bit success, rd_wr;
    success = randomize(addr, data, rd_wr)
              with { addr == 16'h1234; data == 32'hCAFE_F00D; rd_wr == 1; };
    $display("success=%0d", success);
    return rd_wr;
  endfunction

  initial begin
    bit r;
    r = gen_stim();
    $display("addr=%h data=%h rd_wr=%b", addr, data, r);
  end
endmodule
