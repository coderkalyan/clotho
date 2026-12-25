// The file name and the type can be integral values. The vectors are wider than the
// text, so their leading bytes are zero and are not part of it.
module fopen_vector_arguments;
  logic [8*100:1] name;
  logic [31:0] kind;
  integer f;

  task show(string file);
    integer r, ch;
    r = $fopen(file, "r");
    $write("[");
    ch = $fgetc(r);
    while (ch != -1) begin
      $write("%c", ch[7:0]);
      ch = $fgetc(r);
    end
    $display("]");
    $fclose(r);
  endtask

  initial begin
    name = "file_output_and_string_formatting_fopen_vector_arguments.txt";
    kind = "a";
    f = $fopen("file_output_and_string_formatting_fopen_vector_arguments.txt", "w");
    $fwrite(f, "literals");
    $fclose(f);
    f = $fopen(name, "a");
    $fwrite(f, ",vector name");
    $fclose(f);
    f = $fopen("file_output_and_string_formatting_fopen_vector_arguments.txt", kind);
    $fwrite(f, ",vector type");
    $fclose(f);
    show("file_output_and_string_formatting_fopen_vector_arguments.txt");
  end
endmodule
