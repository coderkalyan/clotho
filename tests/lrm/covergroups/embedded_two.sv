// A class can have two covergroups, each sampled by its own event.
module top;
  class MC;
    bit x;
    bit clk;
    bit e;
    covergroup cv1 @(posedge clk);
      one: coverpoint x { bins b = {1}; }
    endgroup
    covergroup cv2 @e;
      one: coverpoint x { bins b = {1}; }
    endgroup
    function new();
      cv1 = new;
      cv2 = new;
    endfunction
  endclass
  MC o;
  initial begin
    o = new;
    o.x = 1;
    #1 o.e = 1;
    #1 $display("e:   cv1=%0.0f cv2=%0.0f", o.cv1.one.get_inst_coverage(), o.cv2.one.get_inst_coverage());
    #1 o.clk = 1;
    #1 $display("clk: cv1=%0.0f cv2=%0.0f", o.cv1.one.get_inst_coverage(), o.cv2.one.get_inst_coverage());
  end
endmodule
