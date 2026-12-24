module test;
  typedef struct { int id; bit [3:0] kind; byte value; } item_t;
  item_t s;

  task show;
    case (s) matches
      '{.*, 4'd0, .v}      : $display("kind 0: %0d", v);
      '{value:.v, id:.i}   : $display("id %0d value %0d", i, v);
    endcase
  endtask

  initial begin
    s = '{1, 4'd0, 8'd5};
    show;
    s = '{2, 4'd3, -8'sd6};
    show;
  end
endmodule
