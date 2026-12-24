// 15.5.5.3: an event tested for a Boolean value is 0 if it is null and 1
// otherwise, whether or not it has been triggered.
module t;
   event e;
   initial begin
      if (e) $display("untriggered: 1");
      else $display("untriggered: 0");
      e = null;
      if (e) $display("null: 1");
      else $display("null: 0");
   end
endmodule
